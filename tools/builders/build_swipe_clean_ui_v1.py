#!/usr/bin/env python3
"""
build_swipe_clean_ui_v1.py — Build, Host-Test, WSL2-QEMU-AArch64 Real-Cave-Test,
                             Capstone-Audit, Cross-Module Collision-Audit & Stage
                             Wave 32.3: Smart Progressive Horizontal Touch-Swipe Clean UI
                             (`swipe_clean_ui_c2_v1`: Levels 18/19/20, appFw.so)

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

STAGE_DIR  = _paths.work_dir("build_swipe_clean_ui_v1")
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

DESIGN     = "swipe_clean_ui_c2_v1"
CAVE_VA    = 0x01654C00
CAVE_MAX   = 2048  # Verified 100%-free .rela.dyn tail gap 0x01654C00..0x016553FF (strictly below arcade_optin @ 0x01655400)

HOOK_HIDE_R = 0x020E1078  # scr0132_0001_controller HIDE_ICON_RIGHT (Event 0x020F010D)
HOOK_HIDE_L = 0x020E0FFC  # scr0132_0001_controller HIDE_ICON_LEFT  (Event 0x020F010B)
HOOK_SHOW_R = 0x020E0E60  # scr0132_0001_controller SHOW_ICON_RIGHT (Event 0x020F010C)
HOOK_SHOW_L = 0x020E0DE4  # scr0132_0001_controller SHOW_ICON_LEFT  (Event 0x020F010A)
HOOK_BASE_020F      = 0x01AC6A7C  # Base 0x01AC66F0 0x020F0000 dispatch (Movie/S&Q/EVF 0x020F010A..010D)
HOOK_BASE_020F_CONT = 0x01AC67D4  # Base 0x01AC66F0 sub-controller vtable tail-call
STOCK_PROLOGUE_U32  = 0xA9BC7BFD  # stp x29, x30, [sp, #-0x40]!
STOCK_BASE_020F_U32 = 0xF9404260  # ldr x0, [x19, #0x80]

LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FORBIDDEN_NVRAM_U32 = (0x036830A8, 0x0250BB00, 0x02CF195C, 0x02CF01FC, 0x0165EB40, 0x035AA8C0, 0x01C2732C)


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


def audit_cave_isa(cave_bytes: bytes, syms: dict):
    code_off = syms["cave_code_start"] - CAVE_VA
    code_end = syms["cave_code_end"] - CAVE_VA
    assert code_off == 8 and code_end > code_off and ((code_end - code_off) % 4) == 0
    code = cave_bytes[code_off:code_end]
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    count = 0
    for ins in md.disasm(code, CAVE_VA + code_off):
        count += 1
        mn = ins.mnemonic.lower()
        assert mn != "adrp", f"Forbidden ADRP in cave @ 0x{ins.address:x}"
        assert not any(mn.startswith(p) for p in LSE_PREFIXES), f"Forbidden LSE {mn} @ 0x{ins.address:x}"
        assert not re.search(r"\b[vqdshb]\d+\b", ins.op_str), f"Forbidden FP/SIMD in cave @ 0x{ins.address:x}: {ins.op_str}"
        assert mn != "svc", f"Unexpected SVC in cave @ 0x{ins.address:x}"
        assert mn != "bl", f"Forbidden BL (clobbers x30!) in cave @ 0x{ins.address:x}"
    assert count == len(code) // 4, f"Undecodable cave instruction: decoded {count} vs {len(code)//4}"
    for bad_u32 in FORBIDDEN_NVRAM_U32:
        assert struct.pack("<I", bad_u32) not in cave_bytes, f"Forbidden NVRAM addr 0x{bad_u32:x} in cave!"
    assert b"Backup_write" not in cave_bytes and b"LICENSE_TYPE" not in cave_bytes
    print(f"  Capstone ISA audit PASSED: {count} instructions, 0 ADRP, 0 LSE, 0 FP/SIMD, 0 SVC, 0 BL, 0 NVRAM")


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
PROVIDE(target_hide_right_cont = 0x{HOOK_HIDE_R + 4:x});
PROVIDE(target_hide_left_cont  = 0x{HOOK_HIDE_L + 4:x});
PROVIDE(target_show_right_cont = 0x{HOOK_SHOW_R + 4:x});
PROVIDE(target_show_left_cont  = 0x{HOOK_SHOW_L + 4:x});
PROVIDE(target_base_020f_cont  = 0x{HOOK_BASE_020F_CONT:x});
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
             "-c", str(_paths.find_file("swipe_clean_ui_cave.S")), "-o", str(obj_p)])
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", str(obj_p), "-o", str(elf_p)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)])

        eb = elf_p.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 40)
        e_shent, e_shnum, _ = struct.unpack_from("<HHH", eb, 58)
        want = {
            "cave_start", "cave_code_start", "cave_code_end",
            "tramp_hide_right", "tramp_hide_left", "tramp_show_right", "tramp_show_left",
            "tramp_movie_020f",
        }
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
        assert struct.unpack_from("<II", cave_bytes, 0) == (0x55435753, 1)
        audit_cave_isa(cave_bytes, syms)
        print(f"  AP RX cave PASSED: 0x{CAVE_VA:x}..0x{CAVE_VA + len(cave_bytes):x} ({len(cave_bytes)} B <= {CAVE_MAX} B)")
        return cave_bytes, syms


def build_mp_sites(appfw: bytes, avcam: bytes, cave_bytes: bytes, syms: dict):
    for name, va in (("HIDE_R", HOOK_HIDE_R), ("HIDE_L", HOOK_HIDE_L),
                     ("SHOW_R", HOOK_SHOW_R), ("SHOW_L", HOOK_SHOW_L)):
        got = struct.unpack_from("<I", appfw, va)[0]
        assert got == STOCK_PROLOGUE_U32, f"Unexpected {name} @ 0x{va:x}: 0x{got:08x} != 0x{STOCK_PROLOGUE_U32:08x}"
    got_b020f = struct.unpack_from("<I", appfw, HOOK_BASE_020F)[0]
    assert got_b020f == STOCK_BASE_020F_U32, f"Unexpected BASE_020F @ 0x{HOOK_BASE_020F:x}: 0x{got_b020f:08x}"
    assert struct.unpack_from("<I", appfw, HOOK_BASE_020F_CONT)[0] == 0xF9400003, "Unexpected 0x01AC67D4"
    for name, va, exp in (
        ("PRM_LOCK",       0x02E06CC0, 0xA9B97BFD),
        ("PRM_UNLOCK",     0x02E068CC, 0xA9B97BFD),
        ("PRM_NOTIFY_FF0", 0x02506FF0, 0xA9BC7BFD),
        ("PRM_NOTIFY_218", 0x02506218, 0x52800021),
        ("PROP_FLUSH",     0x024CB494, 0xA9BD7BFD),
        ("CPW_GET_INST",   0x017937FC, 0xA9BD7BFD),
        ("CPW_HIDE_WGT",   0x01793BB4, 0xA9BE7BFD),
        ("GET_DISP_0F3B",  0x0287987C, 0xF002AEA0),
        ("GET_DISP_3552",  0x028A176C, 0xF002AD60),
        ("GET_DISP_3553",  0x028A1794, 0xF002AD60),
        ("SYNC_1A61_FN",   0x02D99664, 0xA9B87BFD),
    ):
        got = struct.unpack_from("<I", appfw, va)[0]
        assert got == exp, f"Unexpected {name} @ 0x{va:x}: 0x{got:08x} != 0x{exp:08x}"

    mp_av = [
        (0x38F760, 0, avcam[0x38F760 : 0x38F770], b""),
        (0x39180C, 0, avcam[0x39180C : 0x39181C], b""),
    ]

    mp_lm = [
        (0x0000000, 0, appfw[0x0 : 0x10], b""),
        # Context guards around all 4 scr0132_0001_controller horizontal swipe handlers
        (HOOK_HIDE_R + 4, 0, appfw[HOOK_HIDE_R + 4 : HOOK_HIDE_R + 20], b""),
        (HOOK_HIDE_L + 4, 0, appfw[HOOK_HIDE_L + 4 : HOOK_HIDE_L + 20], b""),
        (HOOK_SHOW_R + 4, 0, appfw[HOOK_SHOW_R + 4 : HOOK_SHOW_R + 20], b""),
        (HOOK_SHOW_L + 4, 0, appfw[HOOK_SHOW_L + 4 : HOOK_SHOW_L + 20], b""),
        # Context guard around Movie/S&Q/EVF base controller 0x020F0000 dispatch
        (HOOK_BASE_020F + 4, 0, appfw[HOOK_BASE_020F + 4 : HOOK_BASE_020F + 20], b""),
    ]
    # Ordered apply: write cave bytes FIRST, then patch the 4 entry branches LAST!
    for off in range(0, len(cave_bytes), 16):
        chunk = cave_bytes[off : off + 16]
        va = CAVE_VA + off
        mp_lm.append((va, 1, appfw[va : va + len(chunk)], chunk))

    mp_lm.append((HOOK_HIDE_R, 1, appfw[HOOK_HIDE_R : HOOK_HIDE_R + 4], enc_b_a64(HOOK_HIDE_R, syms["tramp_hide_right"])))
    mp_lm.append((HOOK_HIDE_L, 1, appfw[HOOK_HIDE_L : HOOK_HIDE_L + 4], enc_b_a64(HOOK_HIDE_L, syms["tramp_hide_left"])))
    mp_lm.append((HOOK_SHOW_R, 1, appfw[HOOK_SHOW_R : HOOK_SHOW_R + 4], enc_b_a64(HOOK_SHOW_R, syms["tramp_show_right"])))
    mp_lm.append((HOOK_SHOW_L, 1, appfw[HOOK_SHOW_L : HOOK_SHOW_L + 4], enc_b_a64(HOOK_SHOW_L, syms["tramp_show_left"])))
    mp_lm.append((HOOK_BASE_020F, 1, appfw[HOOK_BASE_020F : HOOK_BASE_020F + 4], enc_b_a64(HOOK_BASE_020F, syms["tramp_movie_020f"])))

    # Self-overlap & stock-byte verification
    seen = set()
    for va, k, ob, nb in mp_lm:
        assert appfw[va : va + len(ob)] == ob, f"Stock mismatch @ 0x{va:x}"
        if k == 1:
            assert ob != nb, f"No-op write @ 0x{va:x}"
        for b in range(va, va + len(ob)):
            assert b not in seen, f"Internal mp_lm overlap @ 0x{b:x}"
            seen.add(b)
    assert len(mp_lm) <= 144, f"mp_lm entries {len(mp_lm)} > 144!"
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
        cave_h = td / "swipe_clean_ui_cave_bytes.h"
        cave_h.write_text(
            f"#define SWCU_CAVE_VA      0x{CAVE_VA:x}UL\n"
            f"#define SWCU_TRAMP_HIDE_R 0x{syms['tramp_hide_right']:x}UL\n"
            f"#define SWCU_TRAMP_HIDE_L 0x{syms['tramp_hide_left']:x}UL\n"
            f"#define SWCU_TRAMP_SHOW_R 0x{syms['tramp_show_right']:x}UL\n"
            f"#define SWCU_TRAMP_SHOW_L 0x{syms['tramp_show_left']:x}UL\n"
            f"#define SWCU_TRAMP_MOVIE_020F 0x{syms['tramp_movie_020f']:x}UL\n"
            f"static const unsigned char SWCU_CAVE_BYTES[{len(cave_bytes)}] = {{ {hx(cave_bytes)} }};\n",
            encoding="ascii",
        )
        test_c = _paths.find_file("test_swipe_clean_ui_v1.c")
        exe_host = _paths.host_exe(td / "test_swipe_clean_ui_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(test_c), "-o", str(exe_host)])
        print("  HOST:", run([str(exe_host)], cwd=td).strip())

        a64_test = STAGE_DIR / "_tmp_test_swcu_a64"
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
        f"/* Generated by build_swipe_clean_ui_v1.py: {DESIGN} cave 0x{CAVE_VA:x}..0x{CAVE_VA+len(cave_bytes):x} ({len(cave_bytes)} B), 0 ADRP, 0 LSE, 0 NVRAM. */",
        f'#define MP_DESIGN "{DESIGN}"',
        '#define MP_LIB "appFw.so"',
        "#define MP_LM_ORDERED 1",
        "#define MP_AV_FIRST 0x38f000UL",
        "#define MP_AV_BYTES 0x3000UL",
        "#define MP_MAX 144",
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
        "title": "Wave 45: Smart Progressive Horizontal Touch-Swipe Clean UI (Stills + Movie/S&Q/EVF 0x01AC6A7C)",
        "generated_by": "build_swipe_clean_ui_v1.py", "library": "appFw.so", "levels": [18, 19, 20],
        "nvram_writes": 0, "nand_writes": 0, "cp_patches": 0, "avcam_writes": 0,
        "rx_cave": {
            "va": hex(CAVE_VA), "bytes": len(cave_bytes), "max_bytes": CAVE_MAX,
            "tramp_hide_right": hex(syms["tramp_hide_right"]),
            "tramp_hide_left":  hex(syms["tramp_hide_left"]),
            "tramp_show_right": hex(syms["tramp_show_right"]),
            "tramp_show_left":  hex(syms["tramp_show_left"]),
            "tramp_movie_020f": hex(syms["tramp_movie_020f"]),
            "hooks": [hex(HOOK_HIDE_R), hex(HOOK_HIDE_L), hex(HOOK_SHOW_R), hex(HOOK_SHOW_L), hex(HOOK_BASE_020F)],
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
        ("hook_hide_r_b", enc_b_a64(HOOK_HIDE_R, syms["tramp_hide_right"])),
        ("hook_hide_l_b", enc_b_a64(HOOK_HIDE_L, syms["tramp_hide_left"])),
        ("hook_show_r_b", enc_b_a64(HOOK_SHOW_R, syms["tramp_show_right"])),
        ("hook_show_l_b", enc_b_a64(HOOK_SHOW_L, syms["tramp_show_left"])),
        ("hook_base_020f_b", enc_b_a64(HOOK_BASE_020F, syms["tramp_movie_020f"])),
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
