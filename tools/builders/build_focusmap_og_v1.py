#!/usr/bin/env python3
"""
build_focusmap_og_v1.py — Build, Real-Binary Thumb-2 Simulate, Collision-Check & Dual-Deploy
                          Wave 13 Sony Native Focus Map Open Gate Fix (`focusmap_og_c2_v1`, Levels 16/17)
                          for Sony ILCE-7CM2 (a7C II, Ver. 2.01).

Binary Root Cause (100% Proven in Ver. 2.01 cpapp-b.bin):
  - `appFw.so` `view_mp_focus_map` (0x181bec0) and `cpapp-b.bin` `cpActFocusMap::draw` (0x00169cf0)
    ALREADY render Focus Map into the full active VDF viewport (0x001f9120 -> PIN_DRAWINFO_LAYOUT_INFO:
    640x480 LCD / 640x428 EVF in 3:2 Open Gate; 640x300 LCD / 640x268 EVF in 2.4:1 CinemaScope;
    640x404 LCD / 640x360 EVF in Off 16:9).
  - The jarring inner 16:9 rectangle inside 3:2 Open Gate came from ZUP DSP parameter builder
    `0x00a45230..0x00a4553a` (`0x00a45340..0x00a4536e`): in 3:2 Open Gate (`crop_y = 0, crop_h = 4672`),
    Movie's 16:9 PDAF AFMAP starts at `afmap_y0 ~ 365 > crop_y = 0`, causing `0x00a45344: bls #0xa45370`
    to fall through and stamp `y_margin_prc = 7..8` (out of 90) and `y_margin_fm = 3..4` (out of 45),
    leaving ~43px top & bottom rows of the 80x45 Focus Map bitmap completely blank!

1-Word Surgical Fix (0 cave bytes, 0 NVRAM, 100% RAM-only, clean Level 17 revert):
  - `cpapp-b.bin` 0x00a45344: `14 d9 d4 f8` (`bls #0xa45370`) -> `14 e0 d4 f8` (`b #0xa45370`).
  - Forces `y_margin_prc = 0`, `y_margin_fm = 0`, `active_prc_h = prc_h (90)`, `active_fm_h = fm_h (45)`
    while keeping AFMAP buffer slicing (`[r5+0x90..0x96]`) 100% unchanged and strictly shrinking the
    Q24 inverse step ratios `[r5+0xbc]` & `[r5+0xcc]` (0 AFMAP / PRC / FM / WorkBuf OOB across all modes!).
"""
import hashlib
import json
import re
import struct
import subprocess
import tempfile
from pathlib import Path

import capstone as C

import os as _os
import sys as _sys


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
DEV          = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev"
CPAPP_P      = DEV / "nflasha8_unpacked" / "cpapp-b.bin"
LIBSENCORE_P = DEV / "nflasha15_unpacked" / "lib" / "libsencore.so"

TEST_DESIGNS = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "modding" / "designs"
KIT_DESIGNS  = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "modding" / "designs"
HELPER       = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER   = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2    = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_C2       = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"

DESIGN   = "focusmap_og_c2_v1"
CP_BASE  = 0x00108000
PATCH_VA = 0x00a45344
STOCK_B  = bytes.fromhex("14d9d4f8")  # 0xa45344: bls #0xa45370 ; 0xa45346: ldr.w r2, [r4, #0xa4] (lo half)
PATCH_B  = bytes.fromhex("14e0d4f8")  # 0xa45344: b   #0xa45370 ; 0xa45346: unchanged

FORBIDDEN_NVRAM_TOKENS = (
    "backup_write", "nvram_write", "bk_write", "id_write", "eeprom",
    "flash_write", "nflasha", "mmcblk", "mtdblock",
)
FORBIDDEN_LSE_PREFIXES = (
    "cas", "swp", "ldadd", "ldclr", "ldeor", "ldset",
    "ldsmax", "ldsmin", "ldumax", "ldumin", "stadd", "stclr", "steor", "stset",
)


def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def hx(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in b)


def fmt16(b: bytes) -> str:
    return hx(b.ljust(16, b"\x00"))


def audit_built_so(so_path: Path):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520, f"{so_path.name} exceeded 65,520 B limit: {len(raw)} B!"
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and struct.unpack_from("<H", raw, 18)[0] == 183  # EM_AARCH64

    low = raw.lower()
    for tok in FORBIDDEN_NVRAM_TOKENS:
        assert tok.encode("ascii") not in low, f"ZERO-NVRAM AUDIT FAILED: '{tok}' in {so_path.name}!"

    e_phoff, e_shoff = struct.unpack_from("<QQ", raw, 32)
    e_phent, e_phnum, e_shent, e_shnum, e_shstr = struct.unpack_from("<HHHHH", raw, 54)
    dyn_off = dyn_sz = 0
    for i in range(e_phnum):
        p = struct.unpack_from("<IIQQQQQQ", raw, e_phoff + i * e_phent)
        if p[0] == 2:
            dyn_off, dyn_sz = p[2], p[5]
    assert dyn_off > 0

    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    text_sec = None
    dynstr_off = 0
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, _, _, sh_addr, sh_off, sh_sz, _, _, _, _ = struct.unpack_from("<IIQQQQIIQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm == ".text":
            text_sec = (sh_addr, sh_off, sh_sz)
        elif nm == ".dynstr":
            dynstr_off = sh_off

    soname_idx = None
    for off in range(dyn_off, dyn_off + dyn_sz, 16):
        tag, val = struct.unpack_from("<qQ", raw, off)
        if tag == 0:
            break
        if tag == 14:
            soname_idx = val
    assert soname_idx is not None and dynstr_off > 0
    soname = raw[dynstr_off + soname_idx : raw.index(b"\x00", dynstr_off + soname_idx)].decode("ascii")
    assert soname == "libJit.so", f"{so_path.name}: DT_SONAME={soname}"

    if text_sec:
        va0, off0, sz = text_sec
        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
        so_lse = [(hex(i.address), i.mnemonic) for i in md.disasm(raw[off0 : off0 + sz], va0)
                  if i.mnemonic.startswith(FORBIDDEN_LSE_PREFIXES)]
        assert len(so_lse) == 0, f"{so_path.name}: forbidden ARMv8.1 LSE instructions: {so_lse}"


def audit_peer_cpapp_collisions(words, guards):
    ours_write = {}
    ours_guard = {}
    for va, ob, _ in words:
        for b in range(va, va + len(ob)):
            ours_write[b] = f"write@0x{va:08x}"
    for ga, gb in guards:
        for b in range(ga, ga + len(gb)):
            ours_guard[b] = f"guard@0x{ga:08x}"

    scanned = 0
    collisions = []
    for hdir in (HELPER, KIT_HELPER):
        if not hdir.is_dir():
            continue
        for hp in sorted(hdir.glob("expected_words_*.h")):
            if hp.name == f"expected_words_{DESIGN}.h":
                continue
            txt = hp.read_text(encoding="utf-8", errors="replace")
            scanned += 1
            wm = re.search(r"ram_words\[\]\s*=\s*\{(.*?)\};", txt, re.S)
            if wm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,", wm.group(1)):
                    va = int(m.group(1), 16)
                    for b in range(va, va + 4):
                        if b in ours_write or b in ours_guard:
                            collisions.append((f"{hdir.name}/{hp.name}", f"write@0x{va:x}", ours_write.get(b, ours_guard.get(b))))
                            break
            gm = re.search(r"ram_guards\[\]\s*=\s*\{(.*?)\};", txt, re.S)
            if gm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(\d+)\s*,", gm.group(1)):
                    ga, gl = int(m.group(1), 16), int(m.group(2))
                    for b in range(ga, ga + gl):
                        if b in ours_write:
                            collisions.append((f"{hdir.name}/{hp.name}", f"guard@0x{ga:x}+{gl}", ours_write[b]))
                            break

    assert len(collisions) == 0, f"CPAPP COLLISIONS DETECTED: {collisions}"
    print(f"CROSS-MODULE CPAPP COLLISION AUDIT PASSED: 0 write/guard collisions across {scanned} peer expected_words_*.h headers!")


def main():
    assert CPAPP_P.is_file(), f"Missing {CPAPP_P}"
    assert LIBSENCORE_P.is_file(), f"Missing {LIBSENCORE_P}"
    cpapp = CPAPP_P.read_bytes()

    # 1. Verify exact Ver. 2.01 stock Thumb-2 instruction & patched encoding via Capstone
    stock_actual = cpapp[PATCH_VA - CP_BASE : PATCH_VA - CP_BASE + 4]
    assert stock_actual == STOCK_B, f"Stock mismatch @ 0x{PATCH_VA:08x}: got {stock_actual.hex()}, want {STOCK_B.hex()}"
    assert (PATCH_VA & 3) == 0

    md_t2 = C.Cs(C.CS_ARCH_ARM, C.CS_MODE_THUMB)
    ins_old = list(md_t2.disasm(STOCK_B[:2], PATCH_VA))
    ins_new = list(md_t2.disasm(PATCH_B[:2], PATCH_VA))
    assert len(ins_old) == 1 and ins_old[0].mnemonic == "bls" and ins_old[0].op_str == "#0xa45370", ins_old
    assert len(ins_new) == 1 and ins_new[0].mnemonic == "b"   and ins_new[0].op_str == "#0xa45370", ins_new
    # Confirm the second halfword (0x00a45346..0x00a45349: ldr.w r2, [r4, #0xa4]) is preserved verbatim
    assert STOCK_B[2:4] == PATCH_B[2:4] == bytes.fromhex("d4f8")
    print(f"Capstone Thumb-2 audit PASSED: 0x{PATCH_VA:08x}: '{ins_old[0].mnemonic} {ins_old[0].op_str}' -> '{ins_new[0].mnemonic} {ins_new[0].op_str}'")

    # 2. Compile & run Real-Binary Thumb-2 Execution & Zero-OOB Simulator (test_focusmap_og_v1.c)
    with tempfile.TemporaryDirectory() as td:
        exe = Path(td) / "test_focusmap_og_v1.exe"
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             str(TESTS / "test_focusmap_og_v1.c"), "-o", str(exe)])
        print(run([str(exe), str(CPAPP_P)]).strip())

    # 3. Build 1 write word + 4 strict non-overlapping 16B guards around 0x00a45230..0x00a4537f
    words = [
        (PATCH_VA, STOCK_B, PATCH_B),
    ]
    guards = [
        (0x00a45230, cpapp[0x00a45230 - CP_BASE : 0x00a45240 - CP_BASE]),  # ZUP alignment prologue
        (0x00a45334, cpapp[0x00a45334 - CP_BASE : 0x00a45344 - CP_BASE]),  # immediately before 0x00a45344
        (0x00a45348, cpapp[0x00a45348 - CP_BASE : 0x00a45358 - CP_BASE]),  # immediately after 0x00a45347
        (0x00a45370, cpapp[0x00a45370 - CP_BASE : 0x00a45380 - CP_BASE]),  # branch target (y_margin = 0)
    ]
    for ga, gb in guards:
        assert len(gb) == 16 and cpapp[ga - CP_BASE : ga - CP_BASE + 16] == gb
        assert not (ga < PATCH_VA + 4 and PATCH_VA < ga + 16), f"Guard 0x{ga:x} overlaps patch!"

    # 4. Cross-module collision check across ALL peer cpapp expected_words_*.h
    audit_peer_cpapp_collisions(words, guards)

    # 5. Emit expected_words_focusmap_og_c2_v1.h to BOTH helper/ dirs
    h_lines = [
        f"/* Generated by build_focusmap_og_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01 Sony Native Focus Map Open Gate Fix). */",
        f'#define WORDS_DESIGN "{DESIGN}"',
        "struct ram_word { u32 address; u8 stock[4]; u8 changed[4]; };",
        "static const struct ram_word ram_words[] = {",
    ]
    for va, ob, nb in words:
        h_lines.append(f"    {{ 0x{va:08x}, {{ {hx(ob)} }}, {{ {hx(nb)} }} }},")
    h_lines.append("};")
    h_lines.append("struct ram_guard { u32 address; u32 len; u8 bytes[16]; };")
    h_lines.append("static const struct ram_guard ram_guards[] = {")
    for ga, gb in guards:
        h_lines.append(f"    {{ 0x{ga:08x}, {len(gb)}, {{ {fmt16(gb)} }} }},")
    h_lines.append("};")
    h_txt = "\n".join(h_lines) + "\n"
    for hdir in (HELPER, KIT_HELPER):
        (hdir / f"expected_words_{DESIGN}.h").write_text(h_txt, encoding="utf-8", newline="\n")

    # 6. Emit focusmap_og_c2_v1.json to BOTH designs/ dirs
    des_doc = {
        "design": DESIGN,
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "title": "Sony Native Focus Map Full-Frame 3:2 Open Gate & 2.4:1 CinemaScope Coverage (ZUP y_margin Unlock)",
        "kind": "ram_words",
        "artifact": "cpapp-b.bin, RAM only (0 NVRAM writes)",
        "generated_by": "build_focusmap_og_v1.py",
        "root_cause": {
            "zup_param_builder_va": "0x00a45230",
            "branch_va": "0x00a45344",
            "stock_insn": "bls #0xa45370 (14 d9)",
            "patched_insn": "b #0xa45370 (14 e0)",
            "effect": "Eliminates blank 3..4 top/bottom Focus Map rows (y_margin_fm) in 3:2 Open Gate -> full 45/45 edge-to-edge coverage on 640x480 LCD & 640x428 EVF; bit-identical in Off 16:9; 0 bar bleed in 2.4:1 CinemaScope; 0 AFMAP/PRC/FM/WorkBuf OOB.",
        },
        "sites":  [{"ram_address": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for va, ob, nb in words],
        "guards": [{"ram_address": f"0x{ga:x}", "bytes": gb.hex()} for ga, gb in guards],
    }
    j_txt = json.dumps(des_doc, indent=2) + "\n"
    for ddir in (TEST_DESIGNS, KIT_DESIGNS):
        if ddir.is_dir():
            (ddir / f"{DESIGN}.json").write_text(j_txt, encoding="utf-8", newline="\n")

    # 7. Cross-compile Levels 16 & 17 .so, audit, & dual-deploy byte-identically!
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53",
        "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib",
        "-ffreestanding", "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    pins = {}
    for lv in (16, 17):
        out_so = HELPER_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
        run(cc_so + [
            f"-DLEVEL={lv}",
            f'-DWORDS_H="expected_words_{DESIGN}.h"',
            "readcheck.c", str(LIBSENCORE_P),
            "-o", str(out_so),
        ], cwd=KIT_HELPER)
        audit_built_so(out_so)
        data = out_so.read_bytes()
        sha = hashlib.sha256(data).hexdigest()
        (KIT_C2 / out_so.name).write_bytes(data)
        assert (KIT_C2 / out_so.name).read_bytes() == data
        print(f"BUILT & DUAL-DEPLOYED {out_so.name}: {len(data)} B (<= 65520 B), SHA256={sha}")
        pins[lv] = (sha, len(data))

    print(f"\n=== SUMMARY PINS ({DESIGN}) ===")
    for lv, (sha, sz) in pins.items():
        print(f'    ({lv}, "{DESIGN}"): "{sha}",  # {sz} B')


if __name__ == "__main__":
    main()
