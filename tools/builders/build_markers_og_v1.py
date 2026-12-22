#!/usr/bin/env python3
"""
build_markers_og_v1.py — Build, Real-Binary Simulate, Capstone-Audit, Collision-Check & Dual-Deploy
                         Wave 14 Full-Open-Gate & CinemaScope Shooting Markers & Grid Lines Engine
                         (`markers_og_c2_v1`, pure Level 19/20 appFw.so RX cave — 100% RAM-Only, 0 NVRAM)
                         for Sony ILCE-7CM2 (a7C II, Ver. 2.01).

Coverage:
  - Sony Movie Marker Display (0x192): Center Marker (0x193), ALL 15 Aspect Markers (0x194,
    including sleeper_pack 16:9 Movie Aspect Marker), Safety Zone 80%/90% (0x195), Guideframe (0x196).
  - Sony Movie Stock Free Grid Lines ONLY (grid_type 1..4: Rule of 3rds, Square, Diag+Square
    with exact native ROM Diag+Square aspect_id in 0x0375e3a8).
  - STRICT LICENSE EXCLUSION: NEVER touches paid Custom Grid Lines 1-4 (grid_type 5..8 / LICENSE_TYPE_GRIDLINE)!
  - Red REC Frame (view_rec_frame), Touch AF, Focus Frame via model::get_yuv_layout_for_shooting.
  - Strictly Movie-only (SYSTEM_MODE_REC_MOVIE == 3): Stills (2) & Playback (4/5/6) 100% untouched.
  - Mode 0 (Off 16:9) + De-Squeeze Off: 100% bit-for-bit stock pass-through.

Cave Placement (both 100% unreserved across ALL historical & active headers, strictly < .rela.plt 0x01657de0):
  - Slice A: 0x016573e0..0x016575f4 (532 B / 544 B): resolve_og_dsq + compute_vp + tables + literals
  - Slice B: 0x01657c10..0x01657d4c (316 B / 448 B): hook_yuv_layout, hook_grid_line, hook_marker_display + aid table
"""
import bisect
import hashlib
import json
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
sys.path.insert(0, str(TESTS))
import test_markers_og_v1 as T
APPFW_P      = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "appFw.so"

TEST_TOOLS   = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools"
KIT_TOOLS    = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools"

TEST_DESIGNS = TEST_TOOLS / "modding" / "designs"
KIT_DESIGNS  = KIT_TOOLS / "modding" / "designs"
HELPER       = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER   = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_PP    = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
KIT_PP       = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
HELPER_C2    = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_C2       = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_c2"

DESIGN = "markers_og_c2_v1"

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


def fmt16(b: bytes) -> str:
    assert len(b) <= 16
    p = b + b"\x00" * (16 - len(b))
    return ", ".join(f"0x{x:02x}" for x in p)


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

    assert text_sec is not None
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    t_addr, t_off, t_sz = text_sec
    insns = list(md.disasm(raw[t_off : t_off + t_sz], t_addr))
    assert len(insns) * 4 == t_sz, f"{so_path.name}: .text decode gap ({len(insns)*4} vs {t_sz})!"
    for ins in insns:
        m = ins.mnemonic.lower()
        for pfx in FORBIDDEN_LSE_PREFIXES:
            assert not m.startswith(pfx), f"FORBIDDEN ARMv8.1 LSE '{m}' in {so_path.name} @ 0x{ins.address:x}"
    return len(raw), len(insns), hashlib.sha256(raw).hexdigest()


def main():
    appfw = APPFW_P.read_bytes()
    assert hashlib.sha256(appfw).hexdigest() == "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"

    def fw_lm(va: int, n: int) -> bytes:
        assert 0 <= va and va + n <= 0x51A6D00, f"MP_LM VA out of PT_LOAD[0]: 0x{va:x}+{n}"
        return appfw[va : va + n]

    # 1. Parse appFw.so ELF .rela.dyn & .rela.plt for strict zero-overlap verification
    e_shoff = struct.unpack_from("<Q", appfw, 0x28)[0]
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", appfw, 0x3A)
    shstr_off = struct.unpack_from("<Q", appfw, e_shoff + e_shstr * e_shent + 24)[0]
    relas_sorted = []
    rela_plt_va = None
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        nidx = struct.unpack_from("<I", appfw, sh)[0]
        sname = appfw[shstr_off + nidx : appfw.index(b"\x00", shstr_off + nidx)].decode("ascii", "replace")
        if sname in (".rela.dyn", ".rela.plt"):
            sh_addr = struct.unpack_from("<Q", appfw, sh + 16)[0]
            ro, rs = struct.unpack_from("<QQ", appfw, sh + 24)
            if sname == ".rela.plt":
                rela_plt_va = sh_addr
            for off in range(ro, ro + rs, 24):
                r_off, _, _ = struct.unpack_from("<QQq", appfw, off)
                relas_sorted.append(r_off)
    relas_sorted.sort()
    assert rela_plt_va == 0x01657DE0
    assert T.SLICE_A_VA + T.SLICE_A_MAX <= 0x01657600 < rela_plt_va
    assert T.SLICE_B_VA + T.SLICE_B_MAX <= 0x01657DD0 < rela_plt_va

    def has_rela_overlap(va: int, ln: int) -> bool:
        idx = bisect.bisect_right(relas_sorted, va - 8)
        return idx < len(relas_sorted) and relas_sorted[idx] < va + ln

    # 2. Assemble caves & run exhaustive real-binary AArch64 simulation test suite
    sa_bytes, sb_bytes, syms, data_starts = T.assemble_caves()
    n_cave_insns = T.capstone_audit_caves(sa_bytes, sb_bytes, syms, data_starts)
    print(f"Caves built: Slice A 0x{T.SLICE_A_VA:08x}..0x{T.SLICE_A_VA+len(sa_bytes):08x} ({len(sa_bytes)}/{T.SLICE_A_MAX} B), "
          f"Slice B 0x{T.SLICE_B_VA:08x}..0x{T.SLICE_B_VA+len(sb_bytes):08x} ({len(sb_bytes)}/{T.SLICE_B_MAX} B), "
          f"{n_cave_insns} insns, 0 ADRP, 0 LSE.")
    print("--- Running test_markers_og_v1.py ---")
    T.main()
    print("--- test_markers_og_v1.py PASSED ---")

    # 3. Build MP_LM guards & ordered writes (caves FIRST, 3 branch hooks LAST!)
    lm_guards = [
        (0x00000000, fw_lm(0x00000000, 16)),  # appFw.so ELF header
        (0x02D4556C, fw_lm(0x02D4556C, 16)),  # get_yuv_layout_for_shooting pre-hook
        (0x02D45580, fw_lm(0x02D45580, 16)),  # get_yuv_layout_for_shooting epilogue
        (0x023D3A98, fw_lm(0x023D3A98, 16)),  # translator_grid_line pre-hook
        (0x023D3AAC, fw_lm(0x023D3AAC, 16)),  # translator_grid_line post-hook
        (0x023D5C40, fw_lm(0x023D5C40, 16)),  # translator_marker_display pre-hook
        (0x023D5C54, fw_lm(0x023D5C54, 16)),  # translator_marker_display post-hook + epilogue
    ]

    lm_writes = []
    # Slice A chunks (FIRST)
    for off in range(0, len(sa_bytes), 16):
        chunk = sa_bytes[off : off + 16]
        va = T.SLICE_A_VA + off
        ob = fw_lm(va, len(chunk))
        assert ob != chunk, f"Unexpected identical 16B chunk in Slice A @ 0x{va:08x}"
        lm_writes.append((va, ob, chunk))
    # Slice B chunks (SECOND)
    for off in range(0, len(sb_bytes), 16):
        chunk = sb_bytes[off : off + 16]
        va = T.SLICE_B_VA + off
        ob = fw_lm(va, len(chunk))
        assert ob != chunk, f"Unexpected identical 16B chunk in Slice B @ 0x{va:08x}"
        lm_writes.append((va, ob, chunk))
    # 3 single-word 4B branch hooks (STRICTLY LAST; reversed on Level 20!)
    hook_specs = [
        (T.HOOK_YUV_VA,  syms["hook_yuv_layout"]),
        (T.HOOK_GRID_VA, syms["hook_grid_line"]),
        (T.HOOK_MK_VA,   syms["hook_marker_display"]),
    ]
    for hva, tgt in hook_specs:
        ob = fw_lm(hva, 4)
        nb = T.enc_b(hva, tgt)
        assert struct.unpack("<I", ob)[0] == T.STOCK_HOOK_WORDS[hva]
        assert ob != nb
        lm_writes.append((hva, ob, nb))

    # 4. Self-overlap & .rela target checks
    for gva, gb in lm_guards:
        assert not has_rela_overlap(gva, len(gb)), f".rela overlap on guard 0x{gva:x}"
        for wva, wb, _ in lm_writes:
            assert not (gva < wva + len(wb) and wva < gva + len(gb)), f"Self guard/write overlap 0x{gva:x} vs 0x{wva:x}"
    for i, (va, ob, nb) in enumerate(lm_writes):
        assert 1 <= len(ob) <= 16 and len(ob) == len(nb) and ob != nb
        assert not has_rela_overlap(va, len(ob)), f".rela overlap on write 0x{va:x}+{len(ob)}"
        for j in range(i + 1, len(lm_writes)):
            va2, ob2, _ = lm_writes[j]
            assert not (va < va2 + len(ob2) and va2 < va + len(ob)), f"Self write overlap 0x{va:x} vs 0x{va2:x}"
    print(f"[.rela + self MP_LM] {len(lm_guards)} guards + {len(lm_writes)} writes -> 0 overlaps.")

    # 5. Exhaustive Cross-Module Collision Audit across ALL appFw.so MP & PB headers (ALL historical + active!)
    SITE_RE = re.compile(r"\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,")
    mine_lm = [(va, len(gb), 0) for va, gb in lm_guards] + [(va, len(ob), 1) for va, ob, _ in lm_writes]
    conflicts = 0
    audited = 0
    seen = set()
    for d in (HELPER, KIT_HELPER):
        if not d.is_dir(): continue
        for hp in sorted(d.glob("expected_mp_*.h")):
            if hp.name == f"expected_mp_{DESIGN}.h" or hp.name in seen: continue
            seen.add(hp.name)
            txt = hp.read_text(encoding="utf8", errors="ignore")
            if '#define MP_LIB "appFw.so"' not in txt: continue
            m = re.search(r"static\s+const\s+struct\s+mp_site\s+mp_lm\[\]\s*=\s*\{(.*?)\};", txt, re.S)
            if not m: continue
            audited += 1
            for o, l, k in SITE_RE.findall(m.group(1)):
                s2, l2, k2 = int(o, 0), int(l, 0), int(k, 0)
                for s1, l1, k1 in mine_lm:
                    if k1 == 0 and k2 == 0: continue
                    if s1 < s2 + l2 and s2 < s1 + l1:
                        print(f"  CONFLICT vs {hp.name}: mine 0x{s1:x}+{l1} k={k1} vs peer 0x{s2:x}+{l2} k={k2}")
                        conflicts += 1
    seen_pb = set()
    for d in (HELPER_PP, KIT_PP):
        if not d.is_dir(): continue
        for hp in sorted(d.glob("expected_pb_*.h")):
            if hp.name in seen_pb: continue
            seen_pb.add(hp.name)
            txt = hp.read_text(encoding="utf8", errors="ignore")
            m = re.search(r"static\s+const\s+struct\s+pb_site\s+pb_s0\[[^\]]*\]\s*=\s*\{(.*?)\};", txt, re.S)
            if not m: continue
            audited += 1
            for o, l, k in SITE_RE.findall(m.group(1)):
                s2, l2, k2 = int(o, 0), int(l, 0), (0 if int(k, 0) == 0 else 1)
                for s1, l1, k1 in mine_lm:
                    if k1 == 0 and k2 == 0: continue
                    if s1 < s2 + l2 and s2 < s1 + l1:
                        print(f"  CONFLICT vs {hp.name}: mine 0x{s1:x}+{l1} k={k1} vs peer 0x{s2:x}+{l2} k={k2}")
                        conflicts += 1
    assert conflicts == 0, f"FATAL: {conflicts} cross-module conflicts!"
    print(f"Cross-module audit PASSED: 0 collisions across ALL {audited} appFw.so MP + PB peer headers!")

    # 6. Emit expected_mp_markers_og_c2_v1.h to BOTH helper/ directories
    mp_max = 96
    assert len(lm_guards) + len(lm_writes) <= mp_max
    lines = [
        f"/* Generated by build_markers_og_v1.py — Wave 14 Full-Open-Gate & CinemaScope Shooting Markers & Grid Lines for Sony a7C II Ver. 2.01. "
        f"Slice A 0x{T.SLICE_A_VA:x}..0x{T.SLICE_A_VA+len(sa_bytes):x} ({len(sa_bytes)} B / {T.SLICE_A_MAX} B), "
        f"Slice B 0x{T.SLICE_B_VA:x}..0x{T.SLICE_B_VA+len(sb_bytes):x} ({len(sb_bytes)} B / {T.SLICE_B_MAX} B), "
        f"0 B .data/.bss, 0 ADRP, 0 LSE, 0 NVRAM, 0 paid licenses. */",
        f'#define MP_DESIGN "{DESIGN}"',
        '#define MP_LIB "appFw.so"',
        "#define MP_LM_ORDERED 1",
        "#define MP_AV_FIRST 0x38f000UL",
        "#define MP_AV_BYTES 0x3000UL",
        f"#define MP_MAX {mp_max}",
        "struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };",
        "static const struct mp_site mp_av[] = {",
        "    { 0x38f760, 16, 0, { 0x01, 0x00, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x70, 0x08, 0x00, 0x00, 0x17, 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },",
        "    { 0x39180c, 16, 0, { 0x86, 0x04, 0x00, 0x00, 0x74, 0x04, 0x00, 0x00, 0x77, 0x04, 0x00, 0x00, 0x7a, 0x04, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },",
        "};",
        "static const struct mp_site mp_lm[] = {",
    ]
    for va, gb in lm_guards:
        lines.append(f'    {{ {hex(va)}, {len(gb)}, 0, {{ {fmt16(gb)} }}, {{ {fmt16(b"")} }} }},')
    for va, ob, nb in lm_writes:
        lines.append(f"    {{ {hex(va)}, {len(ob)}, 1, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    lines.append("};")
    hdr_text = "\n".join(lines) + "\n"

    out_h_test = HELPER / f"expected_mp_{DESIGN}.h"
    out_h_kit  = KIT_HELPER / f"expected_mp_{DESIGN}.h"
    out_h_test.write_text(hdr_text, encoding="utf8")
    out_h_kit.write_text(hdr_text, encoding="utf8")
    assert out_h_test.read_bytes() == out_h_kit.read_bytes()
    print(f"Wrote {out_h_test.name} byte-identically to BOTH helper/ dirs (mp_lm={len(lm_guards)+len(lm_writes)} entries).")

    # 7. Emit designs/markers_og_c2_v1.json to BOTH designs/ directories
    design_doc = {
        "design": DESIGN,
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "title": "Full-Open-Gate & CinemaScope Shooting Markers & Free Grid Lines (Movie Only, De-Squeeze Aware)",
        "kind": "mp_lm_ordered",
        "artifact": "appFw.so, RAM only (0 NVRAM writes, 0 paid licenses)",
        "generated_by": "build_markers_og_v1.py",
        "caves": {
            "slice_a": {"va": hex(T.SLICE_A_VA), "size": len(sa_bytes), "max": T.SLICE_A_MAX},
            "slice_b": {"va": hex(T.SLICE_B_VA), "size": len(sb_bytes), "max": T.SLICE_B_MAX},
        },
        "hooks": [
            {"name": "model::get_yuv_layout_for_shooting", "va": hex(T.HOOK_YUV_VA),  "target": hex(syms["hook_yuv_layout"]),     "return": hex(T.RET_YUV_VA)},
            {"name": "translator_grid_line::translate",    "va": hex(T.HOOK_GRID_VA), "target": hex(syms["hook_grid_line"]),      "return": hex(T.RET_GRID_VA)},
            {"name": "translator_marker_display::translate","va": hex(T.HOOK_MK_VA),  "target": hex(syms["hook_marker_display"]), "return": hex(T.RET_MK_VA)},
        ],
        "geometry": {
            "off_16x9":     {"lcd": [0, 38, 640, 404],  "evf": [0, 60, 640, 360],  "hdmi": "stock"},
            "og_3x2":       {"lcd": [0, 0, 640, 480],   "evf": [0, 26, 640, 428],  "hdmi": [50, 0, 540, 480], "grid_aspect_id": 1},
            "cs_2p4x1":     {"lcd": [0, 90, 640, 300],  "evf": [0, 106, 640, 268], "hdmi": [0, 62, 640, 356], "grid_aspect_id": 8},
        },
        "guards": [{"va": hex(va), "len": len(gb), "bytes": gb.hex()} for va, gb in lm_guards],
        "sites":  [{"va": hex(va), "len": len(ob), "old": ob.hex(), "new": nb.hex()} for va, ob, nb in lm_writes],
    }
    json_text = json.dumps(design_doc, indent=2) + "\n"
    out_j_test = TEST_DESIGNS / f"{DESIGN}.json"
    out_j_kit  = KIT_DESIGNS / f"{DESIGN}.json"
    out_j_test.write_text(json_text, encoding="utf8")
    out_j_kit.write_text(json_text, encoding="utf8")
    assert out_j_test.read_bytes() == out_j_kit.read_bytes()
    print(f"Wrote {out_j_test.name} byte-identically to BOTH designs/ dirs.")

    # 8. Cross-compile Freestanding AArch64 Cortex-A53 Level 19 & 20 .so and dual-deploy identically
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53",
        "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib",
        "-ffreestanding", "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    pins = {}
    for lv in (19, 20):
        fname = f"libJit_c2_level{lv}_{DESIGN}.so"
        out_test = HELPER_C2 / fname
        out_kit  = KIT_C2 / fname
        run(cc_so + [
            f"-DLEVEL={lv}", f'-DMP_H="expected_mp_{DESIGN}.h"',
            "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_test),
        ], cwd=HELPER)
        shutil.copy2(out_test, out_kit)
        assert out_test.read_bytes() == out_kit.read_bytes(), f"Dual-deploy mismatch for {fname}"
        sz, n_ins, sha = audit_built_so(out_test)
        audit_built_so(out_kit)
        pins[lv] = (sha, sz, n_ins)
        print(f'    ({lv}, "{DESIGN}"): "{sha}",  # {sz} B ({n_ins} ARM64 insns, DT_SONAME=libJit.so, 0 LSE, 0 NVRAM)')

    print("\nmarkers_og_c2_v1 BUILD, REAL-BINARY SIMULATION, CAPSTONE AUDIT, COLLISION AUDIT & DUAL-DEPLOY PASSED!")


if __name__ == "__main__":
    main()
