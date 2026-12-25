#!/usr/bin/env python3
"""
build_proxy_autogate_v1.py — Build, Host-Test, WSL2-QEMU-AArch64 Real-Cave-Test,
                             Capstone-Audit, Cross-Module Collision-Audit & Stage
                             Wave 32.1: Smart Proxy Auto-Gate + ExcMgr INT_MIN Resume Guard
                             (`proxy_autogate_c2_v1`: Levels 18/19/20, appFw.so)

Strictly Volatile RAM-Only (0 NAND writes, 0 NVRAM writes, 0 paid Sony license touches,
0 av-cam.bin writes, 0 CP patches, 0 menu leaves used, <= 65,520 B, DT_SONAME=libJit.so).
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

STAGE_DIR  = _paths.work_dir("build_proxy_autogate_v1")
MOD_ROOT   = _paths.MOD_ROOT
PY         = _paths.PY
DEV        = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
APPFW_P    = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
AVCAM_P    = DEV / "nflasha3_unpacked" / "av-cam.bin"

KIT_TOOLS  = _paths.UPSTREAM_DIR / "windows" / "tools"
CT6_DIR    = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check"
HELPER     = CT6_DIR / "helper"
HELPER_C2  = CT6_DIR / "helper_c2"
HELPER_PP  = CT6_DIR / "helper_pp"

DESIGN     = "proxy_autogate_c2_v1"
CAVE_VA    = 0x01655A00
CAVE_MAX   = 352

HOOK_PROXY   = 0x03554EF4
HOOK_EXCMGR  = 0x02470F4C
HOOK_EXCMGR2 = 0x02470E4C

LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)


def run(cmd, cwd=None):
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, env=env)
    if r.returncode != 0:
        raise RuntimeError(f"Command failed ({r.returncode}): {cmd}\nSTDOUT:\n{r.stdout}\nSTDERR:\n{r.stderr}")
    return r.stdout


def enc_b_a64(pc: int, target: int) -> bytes:
    delta = target - pc
    assert (delta & 3) == 0 and -(1 << 27) <= delta < (1 << 27), f"B out of range: 0x{pc:x} -> 0x{target:x}"
    return struct.pack("<I", 0x14000000 | ((delta >> 2) & 0x03FFFFFF))


def fmt16(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in (b + b"\x00" * (16 - len(b))))


def hx(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in b)


def audit_cave_isa(cave_bytes: bytes):
    code = cave_bytes[8 : len(cave_bytes) - 20]
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    count = 0
    for ins in md.disasm(code, CAVE_VA + 8):
        count += 1
        mn = ins.mnemonic.lower()
        assert mn != "adrp", f"Forbidden ADRP in cave @ 0x{ins.address:x}"
        assert not any(mn.startswith(p) for p in LSE_PREFIXES), f"Forbidden LSE {mn} @ 0x{ins.address:x}"
        assert not re.search(r"\b[vqdshb]\d+\b", ins.op_str), f"Forbidden FP/SIMD in cave @ 0x{ins.address:x}: {ins.op_str}"
        assert mn != "svc", f"Unexpected SVC in cave @ 0x{ins.address:x}"
    assert count == len(code) // 4, f"Undecodable cave instruction: decoded {count} vs {len(code)//4}"
    assert b"Backup_write" not in cave_bytes and b"LICENSE_TYPE" not in cave_bytes
    print(f"  Capstone ISA audit PASSED: {count} instructions, 0 ADRP, 0 LSE, 0 FP/SIMD, 0 NVRAM")


def audit_built_so(so_path: Path, level: int, needles: list[tuple[str, bytes]]):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520, f"{so_path.name}: {len(raw)} B > 65520 B!"
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and raw[5] == 1
    assert b"libJit.so\x00" in raw, f"{so_path.name}: missing DT_SONAME libJit.so"
    for label, nd in needles:
        assert nd in raw, f"{so_path.name}: missing {label}"
    e_shoff, = struct.unpack_from("<Q", raw, 40)
    e_shent, e_shnum, _ = struct.unpack_from("<HHH", raw, 58)
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        _, _, sh_flags, sh_addr, sh_off, sh_sz = struct.unpack_from("<IIQQQQ", raw, sh)
        if sh_flags & 4:
            for ins in md.disasm(raw[sh_off : sh_off + sh_sz], sh_addr):
                mn = ins.mnemonic.lower()
                assert not any(mn.startswith(p) for p in LSE_PREFIXES), f"{so_path.name}: LSE {mn}"
    assert b"Backup_write" not in raw and b"LICENSE_TYPE" not in raw
    want_tag = {18: "check", 19: "apply", 20: "put back"}[level]
    assert f"level {level}: {want_tag}".encode("ascii") in raw or f"{DESIGN}".encode("ascii") in raw


def build_cave():
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        ld_p = td / "cave.ld"
        ld_p.write_text(f"""
PROVIDE(target_proxy_off_chk   = 0x{HOOK_PROXY + 4:x});
PROVIDE(target_proxy_off_write = 0x{HOOK_PROXY + 12:x});
PROVIDE(target_proxy_on        = 0x{0x03554F3C:x});
PROVIDE(target_excmgr_cont     = 0x{HOOK_EXCMGR + 4:x});
PROVIDE(target_excmgr_ret      = 0x{0x02471050:x});
PROVIDE(target_excmgr2_cont    = 0x{HOOK_EXCMGR2 + 4:x});
PROVIDE(target_excmgr2_ret     = 0x{0x02470F00:x});
SECTIONS {{
    . = 0x{CAVE_VA:x};
    .text : {{ *(.text*) }}
    /DISCARD/ : {{ *(.comment) *(.eh_frame*) *(.note*) }}
}}
""", encoding="ascii")
        obj_p = td / "cave.o"
        elf_p = td / "cave.elf"
        bin_p = td / "cave.bin"
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53",
             "-c", str(_paths.find_file("proxy_autogate_cave.S")), "-o", str(obj_p)])
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", str(obj_p), "-o", str(elf_p)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)])

        eb = elf_p.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 40)
        e_shent, e_shnum, _ = struct.unpack_from("<HHH", eb, 58)
        want = {"cave_start", "tramp_proxy_gate", "tramp_excmgr_guard", "tramp_excmgr_guard2"}
        syms = {}
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            _, sh_type, _, _, sh_off, sh_sz, sh_link, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", eb, sh)
            if sh_type == 2:
                str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
                for off in range(sh_off, sh_off + sh_sz, sh_entsz or 24):
                    st_name, _, _, _, st_val, _ = struct.unpack_from("<IBBHQQ", eb, off)
                    snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                    if snm in want:
                        syms[snm] = st_val
        assert want <= set(syms), f"Missing cave syms: {want - set(syms)}"
        cave_bytes = bin_p.read_bytes()
        assert len(cave_bytes) <= CAVE_MAX, f"Cave {len(cave_bytes)} B > {CAVE_MAX} B!"
        assert struct.unpack_from("<II", cave_bytes, 0) == (0x47585250, 1)
        audit_cave_isa(cave_bytes)
        print(f"  AP RX cave PASSED: 0x{CAVE_VA:x}..0x{CAVE_VA + len(cave_bytes):x} ({len(cave_bytes)} B <= {CAVE_MAX} B)")
        return cave_bytes, syms


def build_mp_sites(appfw: bytes, avcam: bytes, cave_bytes: bytes, syms: dict):
    assert struct.unpack_from("<I", appfw, HOOK_PROXY)[0]   == 0x34000240, "Unexpected 0x03554ef4"
    assert struct.unpack_from("<I", appfw, HOOK_EXCMGR)[0]  == 0xB9800822, "Unexpected 0x02470f4c"
    assert struct.unpack_from("<I", appfw, HOOK_EXCMGR2)[0] == 0xB9800422, "Unexpected 0x02470e4c"

    mp_av = [
        (0x38F760, 0, avcam[0x38F760 : 0x38F770], b""),
        (0x39180C, 0, avcam[0x39180C : 0x39181C], b""),
    ]

    mp_lm = [
        (0x0000000, 0, appfw[0x0 : 0x10], b""),
        (HOOK_PROXY - 8,  0, appfw[HOOK_PROXY - 8  : HOOK_PROXY],      b""),
        (HOOK_PROXY + 4,  0, appfw[HOOK_PROXY + 4  : HOOK_PROXY + 16], b""),
        (HOOK_EXCMGR - 8,  0, appfw[HOOK_EXCMGR - 8  : HOOK_EXCMGR],      b""),
        (HOOK_EXCMGR + 4,  0, appfw[HOOK_EXCMGR + 4  : HOOK_EXCMGR + 16], b""),
        (HOOK_EXCMGR2 - 8, 0, appfw[HOOK_EXCMGR2 - 8 : HOOK_EXCMGR2],     b""),
        (HOOK_EXCMGR2 + 4, 0, appfw[HOOK_EXCMGR2 + 4 : HOOK_EXCMGR2 + 16], b""),
        (0x02470F00,       0, appfw[0x02470F00       : 0x02470F10],       b""),
    ]
    for off in range(0, len(cave_bytes), 16):
        chunk = cave_bytes[off : off + 16]
        va = CAVE_VA + off
        mp_lm.append((va, 1, appfw[va : va + len(chunk)], chunk))
    mp_lm.append((HOOK_PROXY,   1, appfw[HOOK_PROXY   : HOOK_PROXY   + 4], enc_b_a64(HOOK_PROXY,   syms["tramp_proxy_gate"])))
    mp_lm.append((HOOK_EXCMGR,  1, appfw[HOOK_EXCMGR  : HOOK_EXCMGR  + 4], enc_b_a64(HOOK_EXCMGR,  syms["tramp_excmgr_guard"])))
    mp_lm.append((HOOK_EXCMGR2, 1, appfw[HOOK_EXCMGR2 : HOOK_EXCMGR2 + 4], enc_b_a64(HOOK_EXCMGR2, syms["tramp_excmgr_guard2"])))

    for va, k, ob, nb in mp_lm:
        assert appfw[va : va + len(ob)] == ob
        if k == 1:
            assert ob != nb
    return mp_av, mp_lm


def audit_peer_collisions(mp_lm):
    ours_write, ours_guard = {}, {}
    for va, k, ob, _ in mp_lm:
        (ours_write if k else ours_guard).update({b: f"mp_lm@0x{va:x}" for b in range(va, va + len(ob))})
    collisions, scanned = [], 0
    for pdir in (HELPER, HELPER_C2, HELPER_PP, _paths.WORK_ROOT):
        if not pdir.is_dir():
            continue
        for hp in sorted(pdir.rglob("expected_*.h")):
            if hp.name == f"expected_mp_{DESIGN}.h":
                continue
            txt = hp.read_text(encoding="utf-8", errors="replace")
            if '"appFw.so"' not in txt:
                continue
            scanned += 1
            for arr in ("mp_lm", "mp_ld", "pb_s0", "pb_ds"):
                am = re.search(rf"\b{arr}\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
                if not am:
                    continue
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*\{", am.group(1)):
                    va, ln, kd = int(m.group(1), 0), int(m.group(2)), int(m.group(3))
                    for b in range(va, va + ln):
                        if b in ours_write:
                            collisions.append((hp.name, f"{arr} 0x{va:x}+{ln}", ours_write[b]))
                            break
                        if kd != 0 and b in ours_guard:
                            collisions.append((hp.name, f"{arr} 0x{va:x}+{ln}", ours_guard[b]))
                            break
    assert not collisions, f"COLLISIONS: {collisions}"
    print(f"  CROSS-MODULE COLLISION AUDIT PASSED: 0 collisions across {scanned} appFw.so headers!")


def main():
    STAGE_DIR.mkdir(parents=True, exist_ok=True)
    appfw = APPFW_P.read_bytes()
    avcam = AVCAM_P.read_bytes()
    print(f"=== Building {DESIGN} (Levels 18/19/20 MP, appFw.so) ===")

    cave_bytes, syms = build_cave()
    mp_av, mp_lm = build_mp_sites(appfw, avcam, cave_bytes, syms)
    audit_peer_collisions(mp_lm)

    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        cave_h = td / "proxy_autogate_cave_bytes.h"
        cave_h.write_text(
            f"#define PRXG_CAVE_VA      0x{CAVE_VA:x}UL\n"
            f"#define PRXG_TRAMP_PROXY  0x{syms['tramp_proxy_gate']:x}UL\n"
            f"#define PRXG_TRAMP_EXCMGR  0x{syms['tramp_excmgr_guard']:x}UL\n"
            f"#define PRXG_TRAMP_EXCMGR2 0x{syms['tramp_excmgr_guard2']:x}UL\n"
            f"static const unsigned char PRXG_CAVE_BYTES[{len(cave_bytes)}] = {{ {hx(cave_bytes)} }};\n",
            encoding="ascii",
        )
        test_c = _paths.find_file("test_proxy_autogate_v1.c")
        exe_host = _paths.host_exe(td / "test_proxy_autogate_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(test_c), "-o", str(exe_host)])
        print("  HOST:", run([str(exe_host)], cwd=td).strip())

        a64_test = STAGE_DIR / "_tmp_test_prxg_a64"
        try:
            run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-musl", "-static",
                 "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(td), str(test_c), "-o", str(a64_test)])
            if not _paths.skip_qemu():
                wsl_root = "/mnt/c/" + str(MOD_ROOT)[3:].replace("\\", "/")
                wsl_qemu = f"{wsl_root}/qemu-bench/wsl-tools/qemu-aarch64-static"
                wsl_bin  = "/mnt/c/" + str(a64_test.resolve())[3:].replace("\\", "/")
                print("  WSL2 QEMU AArch64 (REAL cave exec):", run(["wsl", "--", wsl_qemu, wsl_bin]).strip())
            else:
                print("  [SKIP] Optional WSL2 QEMU AArch64 check skipped.")
        finally:
            a64_test.unlink(missing_ok=True)

    mp_hdr = STAGE_DIR / f"expected_mp_{DESIGN}.h"
    mp_out = [
        f"/* Generated by build_proxy_autogate_v1.py: {DESIGN} cave 0x{CAVE_VA:x}..0x{CAVE_VA+len(cave_bytes):x} ({len(cave_bytes)} B), 0 ADRP, 0 LSE, 0 NVRAM. */",
        f'#define MP_DESIGN "{DESIGN}"',
        '#define MP_LIB "appFw.so"',
        "#define MP_LM_ORDERED 1",
        "#define MP_AV_FIRST 0x38f000UL",
        "#define MP_AV_BYTES 0x3000UL",
        "#define MP_MAX 64",
        "struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };",
        "static const struct mp_site mp_av[] = {",
    ]
    for va, k, ob, nb in mp_av:
        mp_out.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    mp_out.append("};")
    mp_out.append("static const struct mp_site mp_lm[] = {")
    for va, k, ob, nb in mp_lm:
        mp_out.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    mp_out.append("};")
    mp_hdr.write_text("\n".join(mp_out) + "\n", encoding="ascii", newline="\n")

    des_doc = {
        "design": DESIGN, "build": "a7c2_201", "camera": "ILCE-7CM2 (A7C II), firmware 2.01",
        "title": "Wave 32.1: Smart Proxy Auto-Gate (convert2proxyParams) + ExcMgr INT_MIN Resume Crash Guard",
        "generated_by": "build_proxy_autogate_v1.py", "library": "appFw.so", "levels": [18, 19, 20],
        "nvram_writes": 0, "nand_writes": 0, "cp_patches": 0, "avcam_writes": 0,
        "rx_cave": {
            "va": hex(CAVE_VA), "bytes": len(cave_bytes), "max_bytes": CAVE_MAX,
            "tramp_proxy_gate": hex(syms["tramp_proxy_gate"]),
            "tramp_excmgr_guard": hex(syms["tramp_excmgr_guard"]),
            "tramp_excmgr_guard2": hex(syms["tramp_excmgr_guard2"]),
            "hooks": [hex(HOOK_PROXY), hex(HOOK_EXCMGR), hex(HOOK_EXCMGR2)],
        },
    }
    (STAGE_DIR / f"{DESIGN}.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-std=gnu11", "-Oz",
        "-fno-tree-vectorize", "-mno-outline-atomics", "-Wall", "-Wextra", "-Werror",
        "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    readcheck_c = HELPER / "readcheck.c"
    mp_h_arg = f'-DMP_H="{mp_hdr.resolve().as_posix()}"'
    needles = [
        ("cave_head16", cave_bytes[:16]),
        ("hook_proxy_b", enc_b_a64(HOOK_PROXY, syms["tramp_proxy_gate"])),
        ("hook_excmgr_b", enc_b_a64(HOOK_EXCMGR, syms["tramp_excmgr_guard"])),
        ("hook_excmgr2_b", enc_b_a64(HOOK_EXCMGR2, syms["tramp_excmgr_guard2"])),
    ]
    pins = {}
    for lv in (18, 19, 20):
        out_so = STAGE_DIR / f"libJit_c2_level{lv}_{DESIGN}.so"
        run(cc_so + [f"-DLEVEL={lv}", "-DAVCAM_PHYS=0x401000000UL", mp_h_arg, str(readcheck_c), "-o", str(out_so)])
        audit_built_so(out_so, lv, needles)
        raw = out_so.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print(f"  BUILT STAGED {out_so.name}: {len(raw)} B (<= 65520 B), SHA256={sha}")
        pins[(lv, DESIGN)] = (sha, len(raw), out_so)

    if str(CT6_DIR) not in sys.path:
        sys.path.insert(0, str(CT6_DIR))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(CT6_DIR / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    for (lv, des), (sha, _, _) in pins.items():
        mod.PINS[(lv, des)] = sha
    mod.install()
    for (lv, des), (sha, _, out_so) in sorted(pins.items()):
        so_bytes = out_so.read_bytes()
        mod.R.LIB_SHA256 = sha
        done = mod.R.selftest(so_bytes)
        assert len(done) == 36, f"Level {lv} selftest count {len(done)} != 36"
        print(f"  c2_level_run --selftest Level {lv} ({des}): {len(done)}/36 PASS!")


if __name__ == "__main__":
    main()
